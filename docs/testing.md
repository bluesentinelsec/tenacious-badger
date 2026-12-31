# Testing

Tenacious Badger tests itself with a C17 framework of its own, `badger/test.h`, in
`tests/framework/`, which its SDK carries for the tests of any project
([consuming](consuming.md#testing-your-program)). It has no dependencies, registers test cases without manual
lists, fails fast on request, and exposes every case to CTest so that IDE test
explorers can list, run, debug, and jump to individual cases.

The API reference is the documented header
[`tests/framework/include/badger/test.h`](../tests/framework/include/badger/test.h).

## Writing a test

```c
#include "badger/core.h"

#include "badger/test.h"

TB_TEST(core_sum, adds_small_numbers)
{
    int32_t result = {0};

    TB_TEST_REQUIRE(tb_sum_i32(2, 3, &result));
    TB_TEST_EXPECT_INT(result, ==, 5);
}
```

`TB_TEST(suite, name)` defines a case; its full name is `suite.name`. Put the
case in a test source that is already built, or add a new source (see
[Adding tests](#adding-tests)), and build. There is nothing else to register.

Every test case in the project is part of one executable, `tb_tests`. It runs
all cases, any selection of them, in any order.

Name a case after the behavior it proves, and open each test file with a comment
that says what is being checked and why. A failing test should tell its reader
whether the code or the test is wrong.

## Checks

Every check has two strengths:

- `TB_TEST_EXPECT*` records a failure and continues, so one run reports
  everything that is wrong.
- `TB_TEST_REQUIRE*` records a failure and ends the case. Use it when the rest
  of the case cannot run meaningfully, such as after a failed setup step. It
  works from helper functions at any depth.

| Check | Compares | Example |
| --- | --- | --- |
| `TB_TEST_EXPECT(condition)` | truth of a condition | `TB_TEST_EXPECT(list_is_empty(list))` |
| `TB_TEST_EXPECT_INT(a, op, b)` | signed integers | `TB_TEST_EXPECT_INT(delta, >=, -1)` |
| `TB_TEST_EXPECT_UINT(a, op, b)` | unsigned integers, sizes, counts | `TB_TEST_EXPECT_UINT(length, <=, capacity)` |
| `TB_TEST_EXPECT_HEX(a, op, b)` | unsigned values, reported in hex | `TB_TEST_EXPECT_HEX(hash, ==, 0xCBF29CE4u)` |
| `TB_TEST_EXPECT_FLOAT(a, op, b)` | floating-point values, exactly | `TB_TEST_EXPECT_FLOAT(scale, >, 0.0)` |
| `TB_TEST_EXPECT_FLOAT_NEAR(a, b, tolerance)` | floating-point values, within a tolerance | `TB_TEST_EXPECT_FLOAT_NEAR(length, 1.0, 1e-6)` |
| `TB_TEST_EXPECT_POINTER(a, op, b)` | addresses | `TB_TEST_REQUIRE_POINTER(node, !=, NULL)` |
| `TB_TEST_EXPECT_STRING(a, op, b)` | NUL-terminated strings | `TB_TEST_EXPECT_STRING(name, ==, "badger")` |
| `TB_TEST_EXPECT_BYTES(a, b, size)` | byte ranges | `TB_TEST_EXPECT_BYTES(output, expected, sizeof(expected))` |
| `TB_TEST_EXPECT_TRAP(body, context, text)` | that code hits a fatal condition | see [Contract violations](#contract-violations) |

`op` is a C comparison operator: `==`, `!=`, `<`, `<=`, `>`, or `>=`. Replace
`EXPECT` with `REQUIRE` for the fatal form. Operands are evaluated exactly once.

Prefer a typed check to `TB_TEST_EXPECT(a == b)`: it reports both values.

```
sum_test.c(31): error: core_sum.adds_small_numbers: TB_TEST_EXPECT_INT(result, ==, 5) failed with 6 == 5
```

Pick the check by the type of the operands. GCC and Clang reject a sign-changing
conversion, so passing a `size_t` to `TB_TEST_EXPECT_INT` fails the build instead
of comparing the wrong values.

Two more macros end a case immediately:

- `TB_TEST_FAIL("unexpected tag %d", tag)` fails it with a formatted message.
- `TB_TEST_SKIP("needs a GPU adapter")` marks it skipped. Skips appear in the
  summary and in CTest, which keeps a case that cannot run here visible.

## Many inputs

Foundation code is tested with many inputs of varied shape. Two tools keep the
resulting failures readable.

**Context.** `TB_TEST_CONTEXT(format, ...)` describes the input now under test.
Every later failure in the case repeats it. Set it at the top of each loop
iteration:

```c
for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
{
    TB_TEST_CONTEXT("row %zu: \"%s\"", index, rows[index].text);
    TB_TEST_EXPECT_UINT(text_length(rows[index].text), ==, rows[index].length);
}
```

```
text_test.c(40): error: text.measures_length: TB_TEST_EXPECT_UINT(...) failed with 4 == 5
    context: row 7: "naÃ¯ve"
```

**Deterministic random inputs.** `tb_test_random_u64()`,
`tb_test_random_below(bound)`, `tb_test_random_between(minimum, maximum)`, and
`tb_test_random_bytes(buffer, size)` draw from a sequence that depends only on
the run's seed and the case's name. A case sees the same values on every
platform, whichever other cases run, in whatever order.

The seed is fixed by default, so CI is reproducible. A failed case prints the
command-line arguments that replay it:

```
[ FAILED  ] ring.survives_random_operations: 1 of 5210 checks failed; rerun with: ring.survives_random_operations --seed 0x7462746573740001
```

Explore new inputs with `--seed time` or `--repeat 100` (each round adds one to
the seed). Good randomized tests compare the code under test with a simple
reference implementation, and bias some inputs toward limits where decisions
are made. `tests/core/sum_test.c` shows both.

## Contract violations

Engine code states its preconditions with `TB_ASSERT` (see
`include/badger/assert.h`). A test proves that a violation is caught with a trap
check. The violating code goes in its own function:

```c
static void sum_into_null(void *context)
{
    (void)context;
    (void)tb_sum_i32(1, 2, NULL);
}

TB_TEST(core_sum, null_output_violates_the_contract)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the engine was built without assertions");
    }
    TB_TEST_EXPECT_TRAP(sum_into_null, NULL, "result != NULL");
}
```

The last argument is text the failure message must contain, which proves the
intended assertion fired rather than some other one. Release builds compile
assertions out, so the case skips itself there.

Engine test executables install an assertion handler that reports a failed
`TB_ASSERT` to the framework (`tests/support/engine_main.c`). An assertion that
no check expected fails the running case, at the location of the assertion, and
the run continues with the next case.

A trap leaves the code under test with a non-local jump. Nothing after the
failing statement runs and nothing it acquired is released, so keep trap bodies
to the one call that violates the contract.

## Threads in tests

The checks are for the thread that runs the case. A thread that a case starts
with `tb_thread_create` must not call `TB_TEST_EXPECT` or any other check: it
records what it saw in memory that the case gave it, and the case checks the
record after `tb_thread_join`. Join every thread before a `TB_TEST_REQUIRE`
or `TB_TEST_FAIL` can end the case, because ending it leaves the function
whose variables the threads are using.

A wait that broken code would never end hangs the whole run. Give such a wait
a time limit with `tb_condition_wait_for`, generous enough that no working
machine reaches it, and fail the case when it is reached.
`tests/platform/thread_test.c` shows the pattern.

## Adding tests

To add a case, write a `TB_TEST` in a test source. To add a test source, list
it in `TB_TEST_CASE_SOURCES` in `tests/CMakeLists.txt`:

```cmake
set(TB_TEST_CASE_SOURCES
    core/assert_test.c
    core/sum_test.c
    ...)
```

All of them build into `tb_tests`. One executable keeps the build small and
gives one place to run anything; a new module adds a source file, not a program.

Name suites `<module>_<feature>`, such as `core_sum` or `codec_base64`. Suite
names share one namespace, and this form lets a pattern select a module
(`core_*`) or a feature (`core_sum.*`).

Each case is also the CTest test `<suite>.<name>`, for example
`core_sum.adds_small_numbers`.

**What a module keeps to itself is tested in `tb_internal_tests`.** `tb_tests`
links the engine library and so reaches only what the library exports. A
private part of a module, such as the queue inside the job system, has no
public header and no exported symbol. Its cases are listed in
`TB_INTERNAL_TEST_CASE_SOURCES` and built into a second executable from the
engine's sources, where a case includes a private header by its path under
`src/`, such as `"jobs/deque.h"`. Use it only for what cannot be tested
through the public interface.

Two things cannot be cases of `tb_tests`, because they end the process: the
framework's own failure reports and the engine's default assertion handler. Each
has a small helper executable that a CTest script runs as a child process
(`tb_test_fixture` and `tb_probe`). Follow that pattern for other
behavior that must terminate. `tb_platform_default_probe` does, for the
[default platform adapter](platforms.md#unsupported-platforms), whose every
function reports "not implemented" and ends the process.

### Test data

Most inputs are written in C, or generated into a header by a script in
`tools/` (such as `tests/codec/deflate_vectors.h`). Data that cannot be, such
as a published corpus or archives other tools made, lives under `tests/data/`,
one directory per source, with its license and a README that says where it
came from. Git keeps it byte for byte (`.gitattributes` turns off line-ending
conversion there).

`tb_embed_test_data` in `tests/CMakeLists.txt` builds such files into the
tests, so `tb_tests` still needs nothing beside it:

```cmake
tb_embed_test_data(TB_JSON_SUITE_SOURCE tb_json_suite_files
    jsontestsuite/test_parsing "*.json")
```

It writes a C source that defines `tb_json_suite_files`, an array of
`tb_test_file` (`tests/support/test_data.h`) in the order of the file names,
and `tb_json_suite_files_count`; list the variable it sets among the test
sources. A test declares the array with `extern`. Each file's bytes end in a
zero its length does not count, so text can be read as a C string.

### Golden images

A test of what the renderer draws compares the frame it captures with a
golden image: a frame drawn with D3D12 on WARP, looked at by eye, and kept
in `tests/data/golden/`. A frame matches when
at most 1% of its pixels differ by more than 16 in a channel, since WARP's
results move a little between versions of Windows. A frame that does not
match, or has no golden image, is written beside the tests as
`<name>.actual.bmp`, to look at, and to copy into `tests/data/golden/` as
`<name>.bmp` when it is right. Golden images are 240 by 180 pixels, a size
whole window sizes reach at display scales of 100%, 125%, 150%, 200% and
250%; the test skips at other scales. Tests that check numbers, such as
the units of a light, read single pixels instead, through
`tests/render/display_color.h`, which repeats the output transform.

The same cases run on every backend, against the same golden images and tolerances:
`tests/render/*_frame_test.c` hold them, one `TB_TEST` for each backend, which gives the
case to `golden_draw_on()`. A case makes its device with `golden_backend()` and
`golden_adapter()`: WARP for D3D12 and D3D11, and the GPU for Vulkan, Metal and OpenGL.
One of a backend that the platform has not skips: Linux runs Vulkan's, OpenGL's and the
software renderer's, and macOS Metal's, OpenGL's and the software renderer's. Where the
software renderer draws more simply by design, its golden image is its own
(`lighting_software.bmp`). Vulkan and OpenGL draw on whatever driver is installed: Mesa's
on the processor in CI, the vendor's on a desktop. Without one, as on the hosted Debug
runner of Windows, those cases skip.

### Pictures of a demo

`tests/tools/studio_picture_test.py` runs a demo in the studio and compares its last frame
with a reference in `tests/data/studio/`: how a whole scene looks, where a golden image is
of one thing. The scene is always drawn at 1280 by 720 pixels and then fitted to the window, since
fine detail averages to other colors at another size and a window's depends on the display's
scale. The frame is averaged down to the reference's 80 by 45 parts, which makes the
rounding of a GPU no matter. It matches when its parts are at most 1 of 255 apart on
average and none is over 24 apart. Every GPU we have is within 0.4 and 13, and every
processor within 0.6 and 20. The foundry begins where one view needs much of what
the renderer does: without normal maps a part of it is 33 apart, with lava that does not
glow 53, and without shadows 65. On a processor there are no shadows to miss, and the other
two are 45 and 143 apart.

One reference is for GPUs, and one is for processors, on which the engine begins with less
in a scene; a frame has to match either. With `--write` the script writes a reference
again, to look at before it is kept. A machine without a window or without the renderer
skips the test.

### How cases are found

When a test executable builds, a CMake script scans its `SOURCES` for
`TB_TEST(suite, name)`. From what it finds it generates the registry that the
executable runs and the CTest entry for each case, including the case's file and
line. No compiler extension is involved and the executable is never run to
discover its cases, so registration behaves the same on every compiler and also
works for binaries the build machine cannot execute.

The scan places three rules on a definition:

1. `TB_TEST(` starts its line (indentation is fine).
2. Both names are plain identifiers written on that line. A macro that expands
   to `TB_TEST` is not seen.
3. The definition is not hidden from the compiler by `#if` or a block comment.
   Breaking this rule fails the link with an unresolved `tb_test_case_...`
   symbol. To disable a case, delete it or start it with `TB_TEST_SKIP`.

Two cases with the same `suite.name` in one executable, and an executable with
no cases at all, fail the build with a message.

## Running tests

```sh
ctest --preset debug                       # everything
ctest --preset debug -R '^core_sum\.'      # one suite
ctest --preset debug --stop-on-failure     # stop at the first failed test
```

CTest starts one process per case, which isolates cases from each other and is
what CI runs. Running `tb_tests` directly runs the selected cases in a single
process, which is the fastest loop while working on a module:

```sh
build/debug/bin/tb_tests                            # every case
build/debug/bin/tb_tests 'core_*'                   # one module
build/debug/bin/tb_tests 'core_sum.*'               # one suite
build/debug/bin/tb_tests core_sum.rejects_overflow_and_preserves_the_output
build/debug/bin/tb_tests 'core_assert.*' core_sum.adds_representable_operands
build/debug/bin/tb_tests --list                     # names and source locations
build/debug/bin/tb_tests --fail-fast                # stop at the first failed case
build/debug/bin/tb_tests --help
```

Cases run in the order of the arguments, and in source order within one
pattern, so naming cases is also how to run them in a chosen order. A case that
several arguments match runs once.

| Option | Effect |
| --- | --- |
| `pattern...` | Run cases whose `suite.name` matches any pattern, in the order given. `*` matches any run of characters, `?` exactly one. |
| `--exclude PATTERN` | Leave out matching cases. May be repeated. |
| `--list` | Print the selected cases with their locations and exit. |
| `--fail-fast` | Stop the run at the first failed case. |
| `--break` | Break into the debugger at a failed check. |
| `--seed VALUE` | Seed for random inputs and `--shuffle`: a number, or `time`. |
| `--shuffle` | Run cases in seeded random order, to expose hidden dependencies between them. |
| `--repeat COUNT` | Run the selection `COUNT` times with advancing seeds. |
| `--verbose` | Report every case, not only failures and skips. |

Exit status: `0` passed, `1` a case failed, `2` bad command line or no case
matched, `77` every selected case was skipped.

Output is quiet by default: failures, skips, and a one-line summary.

### Soaking the job system

`jobs_soak.a_service_under_load_ends_clean_and_does_not_grow` is what a
service does all day, for 4,000 rounds: work submitted against a bound
faster than it is done, some of it delayed, some cancelled, some failing, a
heartbeat repeating throughout, and waits with limits. It ends by stopping
everything, and checks that every job ended, that nothing is held, and that
the allocations in use did not grow over the second half of the load. With
the suite it takes a few hundredths of a second.

To soak for longer, repeat it. Each round is a new scheduler, and every case
is checked for leaked allocations when it ends:

```sh
build/debug/bin/tb_tests 'jobs_soak.*' --repeat 40000      # about ten minutes
build/debug/bin/tb_tests 'jobs_*' --repeat 200 --shuffle   # every case of the job system
```

A deadlock shows as a run that does not end; run it under a debugger, or
with a timeout, and look at where the threads are. Under
[ThreadSanitizer](#data-races) the same commands look for races, and the
sanitizer's own report of a lock taken in two orders for deadlocks that did
not happen this time.

## What CI runs

Every pull request and every push to `main` runs two workflows:

- **CI** (`ci.yml`): Debug and Release builds on Windows with MSVC and on
  Linux with GCC and Clang, and the macOS Release build with AppleClang. Each
  runs every test, then installs the SDK and drives it from Python and from
  independent consumers; the Release builds also package the desktop export
  and launch it. Beside them: [the project built as C++](development.md#the-project-as-c), with
  its tests, on all three; static analysis on Windows and Linux, coverage
  on Linux, the build with the default platform adapter, formatting, the
  foundation checks, shader reflection, and, on pull requests, benchmarks
  against the base.
- **Sanitizers** (`sanitizers.yml`): AddressSanitizer on Windows, in two jobs
  that take every second test each, and
  AddressSanitizer with UndefinedBehaviorSanitizer and ThreadSanitizer on
  Linux with GCC and Clang.

Two workflows run only when asked, because their runners are slow or scarce:

| Workflow | Jobs | Decision | Run it |
| --- | --- | --- | --- |
| `macOS extended` | macOS Debug, static analysis, coverage, ASan + UBSan and TSan, all with AppleClang | [0021](decisions/0021-macos-extended-on-demand.md) | Before a release, and after macOS platform work |
| `Windows coverage` | Coverage with MSVC | [0015](decisions/0015-windows-coverage-on-demand.md) | After a change to a Windows adapter |

Start one from the Actions tab, or on a branch from the command line; its
run is listed with `gh run list --workflow <file>`:

```sh
gh workflow run macos-extended.yml --ref <branch>
gh workflow run windows-coverage.yml --ref <branch>
```

A release tag runs CI, Sanitizers and `macOS extended`, and publishes only
when all three pass; Windows coverage is not part of a release.

## IDE integration

The integration rests on three things the framework produces, all standard:

- **One CTest test per case**, named `suite.case`.
- **The source location of each case**, in the CTest property
  `DEF_SOURCE_LINE`, the same property CMake's GoogleTest support sets.
- **Failures in compiler diagnostic form**: `file(line): error: ...` on Windows
  and `file:line: error: ...` elsewhere.

What that gives each tool:

- **VS Code** (CMake Tools): cases appear in the Testing view as a
  `suite > case` tree; each can be run or debugged alone, "Go to Test"
  opens its definition, and a failed check is shown inline at its line. The
  repository's `.vscode/` settings configure the tree, and `launch.json`
  provides debug configurations that stop at the failing check (`--break`).
  Debugging needs the C/C++ extension recommended by the workspace.
- **Visual Studio**: open the folder; Test Explorer lists the CTest cases and
  runs or debugs them. Double-click a failure line in the Output window to open
  its source.
- **CLion**: the CTest cases appear in the "All CTest" run configuration and can
  be run or debugged individually; failure locations in the console are links.
- **Terminals and editors** that understand compiler diagnostics (Vim's
  quickfix, Emacs compilation mode) can step through failures in the output of
  `ctest --output-on-failure` or of a test executable.

The test list refreshes when a build regenerates it, so build after adding a
case.

To debug without an IDE's test integration, start the executable under a
debugger with the case name and `--break`:

```sh
build/debug/bin/tb_tests core_sum.adds_small_numbers --break
```

## Memory in tests

The test executable watches the engine's allocations for every case. The
details are in [Memory allocation](memory.md#in-tests); in short:

- A case that passes its checks but leaves blocks allocated fails with
  `memory leak: 2 blocks allocated by this case and never freed`. A case that
  already failed is not checked, because a failed `REQUIRE` skips the cleanup
  after it.
- `tb_engine_test_fail_allocations_after(n)` makes allocations fail from the
  `n`-th attempt on, to test how code behaves when memory runs out.
- An exhausted fail-fast allocation is a trap whose message starts with
  `out of memory`.
- `tb_test_allocator` is an allocator to hand to a module under test. It checks
  that every block comes back with the size and alignment it was given and that
  nothing is left allocated. When it refuses a fail-fast allocation, the trap
  leaves the code under test holding what it had; `tb_test_allocator_release_all`
  gives those blocks back, so that the case can try the next step.

These are built on case hooks: `tb_test_set_case_hooks` registers functions
that the framework runs before and after every case, inside the case, so they
can use checks. The after hook runs however the body ended.

## Sanitizers

`TB_ENABLE_SANITIZERS=ON` (the `sanitizer` preset) builds instrumented copies of
the test executable, the framework, and the engine sources under test. Their
CTest names end in `.sanitized`. They run under AddressSanitizer, and under
UndefinedBehaviorSanitizer as well on GCC and Clang.

Those targets are compiled with `TB_SANITIZE_ADDRESS` defined. Engine code uses
it to tell AddressSanitizer about memory it manages itself, such as the unused
part of an arena, and a case can use it to skip a check that the sanitizer
would end the process for.

A report from the sanitizer ends the process, so a test that expects one is a
probe: `tb_probe_sanitized` holds cases that misuse memory on purpose, and a
CTest script runs each in a child process and checks for the report.
`tests/core/arena_probe.c` and `tests/ExpectArenaPoison.cmake` are the example
to follow.

### Real PipeWire output with leak detection

On a Linux desktop with a running PipeWire session and an output, the GCC
address-sanitizer build has an opt-in hardware check. Run it as the desktop
user, in the same session as the PipeWire daemon.

```sh
cmake -S . -B build/audio-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_C_COMPILER=gcc -DTB_ENABLE_SANITIZERS=ON
cmake --build build/audio-asan --target tb_check_pipewire_output
```

In a Steam Deck distrobox whose image lacks the host's client configuration,
set `PIPEWIRE_CONFIG_DIR=/run/host/usr/share/pipewire` for the second
command. The socket in `XDG_RUNTIME_DIR` must belong to the active session.

The target runs four silent playback and enumeration cases separately. A
missing daemon or device fails the hardware check. Ordinary CTest runs can
still skip unavailable hardware. Before playback, the target verifies that
the engine's allocation counter and LeakSanitizer both report two deliberate
project leaks. ASan and UBSan remain enabled for each case.

The PipeWire case closes and reopens the backend in one process. The
hardware check runs without library preloads. When a client context loads
libdbus for services such as RTKit, the Linux adapter keeps that library
mapped so its process-wide allocations can be reused on the next open.

### Data races

AddressSanitizer does not see a data race: two threads that touch the same
memory, at least one of them writing, with nothing to order them. A test of
threaded code that passes has shown only that the race did no harm on that
run. ThreadSanitizer finds the race itself, whether or not the threads met.

`TB_ENABLE_THREAD_SANITIZER=ON` (the `thread-sanitizer` preset) builds the same
standalone executables with ThreadSanitizer in place of the other sanitizers;
the two cannot instrument one executable, so each has a build directory of its
own. Every case of `tb_tests` and of the platform adapter's tests runs under
it, with the same `.sanitized` names.

| Compiler | ThreadSanitizer |
| --- | --- |
| GCC and Clang on Linux | Yes; CI runs both on every pull request |
| AppleClang on macOS | Yes; the `macOS extended` workflow runs it when asked, and before every release |
| MSVC | None. The option stops the configuration with a message. |

**Windows is not covered.** The Windows adapter's locks and atomic operations
are never run under a race detector. What is covered there is everything
above the adapters: the same engine code runs under ThreadSanitizer on Linux
and macOS, on their adapters.

A report ends the run with a failure. A case that expects one is a probe, as
with the other sanitizer: `tests/platform/race_probe.c` races on purpose, and
`tests/ExpectDataRace.cmake` checks that the race is reported. The same probe
repeats the work behind a mutex, an atomic value, the start and end of a
thread, and an atomic pointer, and the script checks that none of those is
reported: the sanitizer must understand the engine's own synchronization for
its silence about the real tests to mean anything.

Targets built this way are compiled with `TB_SANITIZE_THREAD` defined, for a
case that must leave out what the sanitizer cannot run.

To keep a threaded test free of races of its own, follow
[Threads in tests](#threads-in-tests): a thread writes only to memory that the
case gave it, and the case reads that memory after joining the thread, or
under the lock that the thread wrote it under.

## Coverage

Every source under `src/` must have at least 80% of its lines of code run by
the tests. CI measures it on Linux on every change, and fails on any file
under the bar. No list of files is kept: a new source is held to the bar from
the change that adds it.

macOS coverage runs only when asked, in the `macOS extended` workflow, and
before every release ([decision 0021](decisions/0021-macos-extended-on-demand.md)):
macOS runners are scarce. Run it after a change to macOS platform code:

```sh
gh workflow run macos-extended.yml --ref <branch>
```

Windows coverage runs only when asked ([decision
0015](decisions/0015-windows-coverage-on-demand.md)): the collector takes over
an hour, so it is not part of CI. Run it locally (below), or start the
`Windows coverage` workflow on a branch, as for a change to a Windows adapter:

```sh
gh workflow run windows-coverage.yml --ref <branch>
```

| Platform | Instrumented by | Read by |
| --- | --- | --- |
| Linux, GCC | `--coverage` | `gcov` |
| macOS, AppleClang | `--coverage` | `llvm-cov gcov` |
| Windows, MSVC | nothing: the tests run under `Microsoft.CodeCoverage.Console`, which ships with Visual Studio | its Cobertura report |

`TB_ENABLE_COVERAGE=ON` adds the flag for GCC and Clang. To measure locally:

```sh
cmake -S . -B build/coverage -DCMAKE_BUILD_TYPE=Debug -DTB_ENABLE_COVERAGE=ON
cmake --build build/coverage --parallel
ctest --test-dir build/coverage
python3 tools/check_coverage.py build/coverage                         # GCC
python3 tools/check_coverage.py build/coverage --gcov "llvm-cov gcov"  # Clang
```

On Windows, from a developer prompt and with any Debug build:

```bat
Microsoft.CodeCoverage.Console collect -o coverage.xml -f cobertura ctest --preset debug
python tools\check_coverage.py --cobertura coverage.xml
```

The check prints a line for every source: its lines of code, how many ran,
and the lines that did not when the file is under the bar.

**Fatal errors are counted.** A process writes its counts when it exits, and
a process that the engine ends through `tb_platform_abort()` does not exit in
that sense. In a coverage build each adapter's abort writes the counts first,
so the lines on the way to a fatal error, which the tests run in child
processes, are counted like any others.

**Lines that no test can reach are marked, with the reason.** Some lines
handle a failure of the operating system that a test cannot arrange: a clock
that cannot be read, a condition variable that cannot be made. They are left
out of the count between two comments:

```c
/* coverage-off: pthread_cond_init fails only when the system is out of memory */
if (error != 0)
{
    tb_linux_condition_fail("...");
}
/* coverage-on */
```

The reason is required, and the check prints how many lines each file leaves
out, so that an exclusion is seen in review and in every run. A line that a
test could reach is not marked: it is tested.

**Two cases fail under the Windows collector**, which moves functions to
watch them, and so breaks a comparison of the addresses of two functions. The
Windows coverage job therefore looks only at what the tests ran; whether they
pass is decided by the ordinary jobs.

## Testing the framework

The framework is tested in `tests/framework/selftest/`:

- Cases that must pass (`*_test.c`, built into `tb_tests`) cover the checks, the command line, pattern
  matching, and the random generator, including its exact output.
- Behavior that only shows when a case fails is checked from the outside.
  `fixture/fixture_tests.c` contains cases that fail, skip, trap, and crash on
  purpose; each function in `RunScenario.cmake` runs it and verifies the exit
  status and the report. The same script tests the source scanner.

When you change what the framework prints or how it exits, update the matching
scenario in the same change.

## Crash identification

A normal run stays quiet for passing cases. If a case aborts or suffers a fatal
memory/arithmetic fault, the runner writes its suite, name, and definition
location to stderr before native termination. Windows uses an unhandled
exception filter and an abort handler; POSIX uses signal handlers with prepared
bytes and async-signal-safe output. Reporting is best effort when stderr is
unusable. Existing handlers remain in control, and installed handlers are
restored after each case. Case workers must finish before the case returns.

`--break` installs no crash reporter, preserving debugger behavior. Sanitized
frameworks install no handlers and instead flush a case breadcrumb to stderr
before execution; sanitizer diagnostics then retain their own handlers and full
reports. This extra output is intentional in sanitizer builds. Crash fixtures
check native exit statuses, identity/location, embedder handlers, restoration,
and the continued appearance of AddressSanitizer diagnostics.
